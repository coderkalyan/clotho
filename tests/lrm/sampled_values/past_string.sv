// The past value of a string is the whole string. The claim holds at the second tick and
// not at the first.
module top;
  bit clk;
  int n = 1;
  string text;

  cover property (@(posedge clk) $past(text) == "cd")
    $display("tick %0d: holds", n);

  initial begin
    text = "cd";
    #5 clk = 1;
    #5 clk = 0;
    n = 2;
    text = "cde";
    #5 clk = 1;
    #5;
  end
endmodule
