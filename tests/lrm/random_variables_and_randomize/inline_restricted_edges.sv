// 18.7, 18.7.1: empty parentheses hold no identifier_list, so the block after
// them is unrestricted and x is the object's. In a restricted block this still
// means the randomized object, whether or not the member is listed.
class C;
  rand int x;
  int y = 5;
endclass

class Caller;
  int y = 100;
  task run(C o, int x);
    int ok;
    ok = o.randomize() with () { x == 3; };
    $display("() x: ok=%0d x=%0d", ok, o.x);
    ok = o.randomize() with (x) { x == this.y; };
    $display("(x) this.y: ok=%0d x=%0d", ok, o.x);
  endtask
endclass

module top;
  C o = new;
  Caller caller = new;

  initial caller.run(o, 77);
endmodule
