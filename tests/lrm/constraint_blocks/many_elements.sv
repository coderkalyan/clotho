// 255 iterations exclude every value of x but 77.
module top;
  class C;
    rand bit [7:0] x;
    bit [7:0] q[$];
    constraint c { foreach (q[i]) x != q[i]; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    for (int v = 0; v < 256; v++)
      if (v != 77) c.q.push_back(8'(v));
    ok = c.randomize();
    $display("ok=%0d x=%0d", ok, c.x);
  end
endmodule
