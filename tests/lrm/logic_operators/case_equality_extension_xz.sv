// 11.4.5, 11.8.4: before ===, an unsigned operand is extended with zeros even if
// its top bit is x, and a signed one with its x or z sign bit.
module t;
  logic [3:0] ux = 4'bxxxx;
  logic [7:0] all_x = 8'bxxxxxxxx;
  logic [7:0] low_x = 8'b0000xxxx;
  logic signed [3:0] sx = 4'sbx101;
  logic signed [7:0] sx8 = 8'sbxxxxx101;
  logic signed [3:0] sz = 4'sbz101;
  logic signed [7:0] sz8 = 8'sbzzzzz101;
  initial begin
    $display("unsigned xxxx === xxxxxxxx: %b", ux === all_x);
    $display("unsigned xxxx === 0000xxxx: %b", ux === low_x);
    $display("signed x101 === xxxxx101: %b", sx === sx8);
    $display("signed z101 === zzzzz101: %b", sz === sz8);
  end
endmodule
