// 4.6 b), 10.4.2, 9.4.5, 9.4.2: updates of a string and of a variable have one order.
module top;
  string s = "a";
  logic a = 0;
  int x = 0, y = 0;

  initial begin
    x <= @(s) 1;
    x <= @(posedge a) 2;
    #1 s <= "b";
    a <= 1;
    #1 $display("string, variable %0d", x);

    a = 0;
    y <= @(posedge a) 1;
    y <= @(s) 2;
    #1 a <= 1;
    s <= "c";
    #1 $display("variable, string %0d", y);
  end
endmodule
