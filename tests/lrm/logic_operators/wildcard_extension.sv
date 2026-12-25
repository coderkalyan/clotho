// 11.4.6, 11.8.4: operands of ==? are extended as for ==. Zeros added to an
// unsigned pattern are not wildcards; copies of an x sign bit are.
module t;
  logic        [7:0] uf5 = 8'hF5;
  logic        [7:0] u05 = 8'h05;
  logic signed [7:0] sf5 = 8'shF5;
  logic        [3:0] upat = 4'bx101;
  logic signed [3:0] spat = 4'sbx101;
  initial begin
    $display("unsigned f5 ==? unsigned x101: %b", uf5 ==? upat);
    $display("unsigned 05 ==? unsigned x101: %b", u05 ==? upat);
    $display("signed f5 ==? signed x101: %b", sf5 ==? spat);
    $display("signed f5 ==? unsigned x101: %b", sf5 ==? upat);
  end
endmodule
