"""Double-click to start the ES-lite Updater (no console window)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
from eslup.gui import main

if __name__ == "__main__":
    sys.exit(main())
