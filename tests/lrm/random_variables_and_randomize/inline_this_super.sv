// 18.7: this and super in an inline block mean the object being randomized, not
// the object whose method makes the call.
class Base;
  int v = 3;
endclass

class Target extends Base;
  int v = 4;
  rand int x, y;
endclass

class CallerBase;
  int v = 200;
endclass

class Caller extends CallerBase;
  int v = 100;
  task run(Target t);
    int ok;
    ok = t.randomize() with { x == this.v; y == super.v; };
    $display("ok=%0d x=%0d y=%0d", ok, t.x, t.y);
  endtask
endclass

module top;
  Target t = new;
  Caller caller = new;

  initial caller.run(t);
endmodule
