// 9.4.2, 9.4.5, 10.4.2: two updates of a string that change its value are two occurrences of
// `@(s)`, also when nothing else is updated between them.
module top;
  string s = "", t = "";
  int x = 0, y = 0;

  initial begin
    x <= repeat (2) @(s) 1;
    #1 s <= "a";
    s <= "b";
    #1 $display("together %0d", x);
    y <= repeat (2) @(s) 1;
    #1 s <= "c";
    t <= "z";
    s <= "d";
    #1 $display("apart %0d", y);
  end
endmodule
