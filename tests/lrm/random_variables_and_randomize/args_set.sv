// 18.11: the arguments of randomize() are the complete set of random variables
// for that call, whether or not they are declared rand. All others are state.
class CA;
  rand byte x, y;
  byte v, w;
  constraint c1 { x < v && y > w; }
endclass

module top;
  CA a = new;
  int ok;

  task show(string tag);
    $display("%s ok=%0d x=%0d y=%0d v=%0d w=%0d", tag, ok, a.x, a.y, a.v, a.w);
  endtask

  task set(byte x, byte y, byte v, byte w);
    a.x = x;
    a.y = y;
    a.v = v;
    a.w = w;
  endtask

  // Each case leaves one legal value for every random variable.
  initial begin
    set(10, 20, -127, 5);
    ok = a.randomize(x);
    show("(x)");
    set(126, -127, 0, 0);
    ok = a.randomize(v, w);
    show("(v, w)");
    set(0, -127, -127, 0);
    ok = a.randomize(w, x);
    show("(w, x)");
    set(1, 5, -128, 0);
    ok = a.randomize(x);
    show("(x) infeasible");
    set(0, 0, -127, 126);
    ok = a.randomize();
    show("()");
  end
endmodule
