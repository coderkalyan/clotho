// 18.7.1: local:: starts the lookup in the scope of the call, also for this and
// super, which then mean the calling object.
class Target;
  int v = 4;
  rand int x, y, z;
endclass

class CallerBase;
  int v = 200;
endclass

class Caller extends CallerBase;
  int v = 100;
  task run(Target t, int x);
    int ok;
    ok = t.randomize() with {
      x == local::x;
      y == local::this.v;
      z == local::super.v;
    };
    $display("ok=%0d x=%0d y=%0d z=%0d", ok, t.x, t.y, t.z);
  endtask
endclass

module top;
  Target t = new;
  Caller caller = new;

  initial caller.run(t, 42);
endmodule
