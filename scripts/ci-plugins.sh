# Shared plugin table for CI (source this file).
# plugin_info <name> sets DIR, TARGET, PRODUCT, RENDER (tool) and SECONDS_DEMO.
plugin_info () {
    case "$1" in
        apep)       DIR=apep;       TARGET=Apep;           PRODUCT=APEP;           RENDER=apep_render;     SECONDS_DEMO=20 ;;
        pleiadic)   DIR=pleiadic;   TARGET=Pleiadic;       PRODUCT=PLEIADIC;       RENDER=pleiadic_render; SECONDS_DEMO=24 ;;
        orrery)     DIR=orrery;     TARGET=Orrery;         PRODUCT=ORRERY;         RENDER=orrery_render;   SECONDS_DEMO=20 ;;
        vectortest) DIR=vectortest; TARGET=VectorCoreTest; PRODUCT=VectorCoreTest; RENDER=vector_render;   SECONDS_DEMO=16 ;;
        *) echo "unknown plugin $1" >&2; return 1 ;;
    esac
}
