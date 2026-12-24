module child;
  string s;
  task automatic add(ref string x);
    x = {x, "!"};
  endtask
  initial #1 add(s);
endmodule

module top;
  child u();
  child v();
  initial begin
    u.s = "a";
    v.s = "b";
    #2 $display("%s %s", u.s, v.s);
  end
endmodule
