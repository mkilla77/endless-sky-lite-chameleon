// ES-lite Stage 2a: VexRiscv configurations for the 10CL025 (see stage2-plan.md, section 6).
// Copied into the VexRiscv source tree by cpu/gen.sh and run there. Arguments are key=value:
//   name, out        module name and output folder
//   icache, dcache   KB; iways, dways
//   fpu, rvc         0/1
//   inj              1 = extra pipeline register before decode (injectorStage)
//   relaxpc          1 = extra fetch stage (relaxedPcCalculation)
//   pred             none, static, dynamic, target (DYNAMIC_TARGET); hist = log2 of the history entries
//   mulbuf           1 = registers around the 32x32 multiplier
//   shift            1 = barrel shifter result already in the memory stage (earlyInjection)
//   bypass           1 = full bypassing, 0 = none from the execute stage
//   srcex            1 = operands selected in the execute stage, 0 = already in decode
//   pessi            1 = simpler hazard checks: any instruction counts as using both sources
//   fpusched         1 = extra register in the FPU's scheduler (schedulerM2sPipe)
//   fpufast          1 = exact loads skip the FPU's rounding stages (cpu/patched, as the next one)
//   fpushort         1 = fmv, fabs, fneg, fmin, fmax too
//   early            1 = data cache refills start with the word asked for, and the CPU goes on when it is here
//   lru              1 = the data cache replaces the way that was not used last (needs early=1)
//   catchall         1 = trap on illegal and misaligned accesses
package vexriscv.eslite

import spinal.core._
import vexriscv.{VexRiscv, VexRiscvConfig, plugin}
import vexriscv.ip.{DataCacheConfig, InstructionCacheConfig}
import vexriscv.ip.fpu.FpuParameter
import vexriscv.plugin._

object EsVex extends App {
  for (line <- args.mkString(" ").split(",").map(_.trim).filter(_.nonEmpty)) {
    val kv = line.split("\\s+").map(_.split("=", 2)).map(a => a(0) -> a(1)).toMap
    def i(k: String, d: Int) = kv.get(k).map(_.toInt).getOrElse(d)
    def b(k: String, d: Int) = i(k, d) != 0
    val fpu = b("fpu", 1); val rvc = b("rvc", 1); val ca = b("catchall", 0)
    val pred = kv.getOrElse("pred", "target") match {
      case "none" => NONE
      case "static" => STATIC
      case "dynamic" => DYNAMIC
      case "target" => DYNAMIC_TARGET
    }
    def cpu() = {
      val config = VexRiscvConfig(plugins = List(
        new StaticMemoryTranslatorPlugin(ioRange = _(31 downto 28) === 0xF),
        new IBusCachedPlugin(
          resetVector = 0x00000000l,
          compressedGen = rvc,
          prediction = pred,
          historyRamSizeLog2 = i("hist", 8),
          relaxPredictorAddress = true,
          injectorStage = b("inj", 1),
          relaxedPcCalculation = b("relaxpc", 0),
          config = InstructionCacheConfig(
            cacheSize = i("icache", 16) * 1024, bytePerLine = 32, wayCount = i("iways", 2),
            addressWidth = 32, cpuDataWidth = 32, memDataWidth = 32,
            catchIllegalAccess = ca, catchAccessFault = ca, asyncTagMemory = false,
            twoCycleRam = false, twoCycleCache = true)),
        new DBusCachedPlugin(
          dBusCmdMasterPipe = true, dBusCmdSlavePipe = true, dBusRspSlavePipe = true,
          config = new DataCacheConfig(
            cacheSize = i("dcache", 16) * 1024, bytePerLine = 32, wayCount = i("dways", 2),
            addressWidth = 32, cpuDataWidth = 32, memDataWidth = 32,
            catchAccessError = ca, catchIllegal = ca, catchUnaligned = ca, earlyRestart = b("early", 0), lastUsed = b("lru", 0))),
        new DecoderSimplePlugin(catchIllegalInstruction = ca),
        new RegFilePlugin(regFileReadyKind = plugin.SYNC, zeroBoot = false, x0Init = true),
        new IntAluPlugin,
        new SrcPlugin(separatedAddSub = false, executeInsertion = b("srcex", 1)),
        new FullBarrelShifterPlugin(earlyInjection = b("shift", 0)),
        new HazardSimplePlugin(
          bypassExecute = b("bypass", 1), bypassMemory = true, bypassWriteBack = true,
          bypassWriteBackBuffer = true,
          pessimisticUseSrc = b("pessi", 0), pessimisticWriteRegFile = b("pessi", 0),
          pessimisticAddressMatch = false),
        new MulPlugin(inputBuffer = b("mulbuf", 0), outputBuffer = b("mulbuf", 0)),
        new MulDivIterativePlugin(genMul = false, genDiv = true, mulUnrollFactor = 32, divUnrollFactor = 1),
        new CsrPlugin(CsrPluginConfig(
          catchIllegalAccess = false, mvendorid = null, marchid = null, mimpid = null, mhartid = null,
          misaExtensionsInit = 0, misaAccess = CsrAccess.NONE,
          mtvecAccess = CsrAccess.READ_WRITE, mtvecInit = null, mepcAccess = CsrAccess.READ_WRITE,
          mscratchGen = true, mcauseAccess = CsrAccess.READ_ONLY, mbadaddrAccess = CsrAccess.NONE,
          mcycleAccess = CsrAccess.NONE, minstretAccess = CsrAccess.NONE,
          ecallGen = true, wfiGenAsWait = false, ucycleAccess = CsrAccess.NONE)),
        new BranchPlugin(earlyBranch = false, catchAddressMisaligned = false),
        new YamlPlugin(kv("name") + ".yaml")
      ))
      if (fpu) config.plugins += new FpuPlugin(
        externalFpu = false, p = FpuParameter(withDouble = false, schedulerM2sPipe = b("fpusched", 0),
          fastLoad = b("fpufast", 0), fastShort = b("fpushort", 0)))
      val c = new VexRiscv(config)
      c.setDefinitionName(kv("name"))
      c
    }
    println("ES-lite configuration: " + line)
    SpinalConfig(targetDirectory = kv("out"),
      defaultConfigForClockDomains = ClockDomainConfig(resetKind = spinal.core.SYNC)).generateVerilog(cpu())
  }
}
