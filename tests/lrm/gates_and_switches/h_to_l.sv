// 28.6, 28.7, 28.12.3: H and L are different outputs, though both have the value x.
// With a pullup on the net, H resolves to 1 and L to x.
module top;
  logic d;
  logic c = 1'bx;
  wire b, b_pulled, n, n_pulled;
  bufif1 g1 (b, d, c);
  bufif1 g2 (b_pulled, d, c);
  nmos   s1 (n, d, c);
  nmos   s2 (n_pulled, d, c);
  pullup u1 (b_pulled), u2 (n_pulled);
  task show;
    #1;
    $display("d=%b bufif1 alone=%v pulled=%b", d, b, b_pulled);
    $display("d=%b nmos   alone=%v pulled=%b", d, n, n_pulled);
  endtask
  initial begin
    d = 1'b1; show;
    d = 1'b0; show;
  end
endmodule
