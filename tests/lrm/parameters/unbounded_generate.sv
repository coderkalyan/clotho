// 6.20.7: $isunbounded guards a generate condition, and $ passes from parameter to parameter.
module m #(parameter int MAX = 0);
  localparam int COPY = MAX;
  if (!$isunbounded(MAX) && (MAX == 0)) begin : g
    task show();
      $display("zero");
    endtask
  end
  else if ($isunbounded(COPY)) begin : g
    task show();
      $display("unbounded");
    endtask
  end
  else begin : g
    task show();
      $display("%0d", MAX);
    endtask
  end
endmodule
module top;
  m u0();
  m #($) u1();
  m #(4) u2();
  initial begin
    u0.g.show();
    u1.g.show();
    u2.g.show();
  end
endmodule
