// 11.4.8, Tables 11-11 to 11-15. Bits of a and b pair every value with every
// other.
module t;
  logic [15:0] a = 16'b0000_1111_xxxx_zzzz;
  logic [15:0] b = 16'b01xz_01xz_01xz_01xz;
  logic [3:0] n = 4'b01xz;
  initial begin
    $display("&  %b", a & b);
    $display("|  %b", a | b);
    $display("^  %b", a ^ b);
    $display("~^ %b", a ~^ b);
    $display("^~ %b", a ^~ b);
    $display("~  %b", ~n);
  end
endmodule
