// 20.8, 11.2.1, 13.4.3: math functions in constant expressions and in a
// constant function.
module top;
  parameter int DEPTH = 100;
  logic [$clog2(DEPTH)-1:0] addr;
  localparam real H = $asin(1.0);
  localparam real A = $atan2(1.0, 2.0);
  localparam int K = $rtoi($ceil($ln(100.0) / $ln(2.0)));
  function automatic int width(int n);
    return $clog2(n) + 1;
  endfunction
  logic [width(200)-1:0] count;
  initial begin
    $display("clog2 width %0d", $bits(addr));
    $display("asin %0.6f", H);
    $display("atan2 %0.6f", A);
    $display("nested %0d", K);
    $display("function width %0d", $bits(count));
  end
endmodule
