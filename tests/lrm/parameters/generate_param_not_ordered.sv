// 6.20.1, 23.10.2.1: a parameter of a generate block is local, so the ordered list passes it by.
module m;
  if (1) begin : g
    parameter int G = 5;
  end
  parameter int P = 1;
  task show();
    $display("%0d %0d", g.G, P);
  endtask
endmodule
module top;
  m #(7) u();
  initial u.show();
endmodule
