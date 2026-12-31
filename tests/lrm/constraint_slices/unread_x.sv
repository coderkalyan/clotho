// A constraint over a slice reads only the selected elements (18.5.7.2, 11.4.13), so x values
// (18.3) in the other elements are no error.
module t;
  class C;
    rand int from_queue, from_dynamic;
    rand logic [3:0] x;
    logic [3:0] q[$] = {4'bxxxx, 4'd1, 4'd2, 4'bxxxx};
    logic [3:0] d[] = '{4'bxxxx, 4'd4, 4'd5, 4'bxxxx};
    int lo = 1, hi = 2;
    constraint c {
      from_queue == q[lo:hi].sum();
      from_dynamic == d[lo +: 2].sum();
      x inside {q[hi:hi]};
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d %0d %0d", ret, c.from_queue, c.from_dynamic, c.x);
  end
endmodule
