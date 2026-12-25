// 4.6 b), 9.4.2, 9.4.5, 15.5.1: each change of a string is an occurrence of its own, so the
// update that the first change releases is created, and performed, first.
module top;
  string a = "", b = "";
  int x = 0, y = 0;

  initial begin
    x <= @(a) 1;
    x <= @(b) 2;
    #1 b = "q";
    a = "q";
    #1 $display("blocking %0d", x);
    y <= @(a) 1;
    y <= @(b) 2;
    #1 b <= "r";
    a <= "r";
    #1 $display("nonblocking %0d", y);
  end
endmodule
