// 20.6.3, 6.20.7: $isunbounded tells a $ parameter from a numeric one. The
// result is one bit, and constant.
module top;
  parameter int P = $;
  parameter int Q = 5;
  parameter int R = P;
  localparam bit U = $isunbounded(P);
  initial begin
    $display("$ %b", $isunbounded(P));
    $display("number %b", $isunbounded(Q));
    $display("copy of $ %b", $isunbounded(R));
    $display("localparam %b", U);
  end
endmodule
