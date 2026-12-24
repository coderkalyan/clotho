// 16.2: there is no immediate restrict statement.
module top;
  logic a = 1;
  logic b = 1;
  initial begin
    restrict (a);
    $display("done");
  end
endmodule
