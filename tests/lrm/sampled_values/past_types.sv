// Past values keep their type and full value. Each claim holds at the second tick and
// not at the first.
module top;
  bit clk;
  int n = 1;
  logic [99:0] wide, first_wide;
  real number;
  logic signed [3:0] nibble;
  bit [1:2] wide_ok, real_ok, signed_ok;

  cover property (@(posedge clk) $past(wide) === first_wide) wide_ok[n] = 1;
  cover property (@(posedge clk) $past(number) == 1.25) real_ok[n] = 1;
  cover property (@(posedge clk) $past(nibble) == -2) signed_ok[n] = 1;

  initial begin
    first_wide = '0;
    first_wide[90] = 1'bx;
    wide = first_wide;
    number = 1.25;
    nibble = -2;
    #5 clk = 1;
    #5 clk = 0;
    n = 2;
    wide[90] = 1'b0;
    number = 1.375;
    nibble = 3;
    #5 clk = 1;
    #5;
    $display("100 bits: holds at ticks %b", wide_ok);
    $display("real: holds at ticks %b", real_ok);
    $display("signed: holds at ticks %b", signed_ok);
  end
endmodule
