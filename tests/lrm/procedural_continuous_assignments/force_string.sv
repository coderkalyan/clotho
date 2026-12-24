// 10.6.2, 6.4: a string variable is singular, so it can be forced.
module top;
  string t = "ab";
  string s = "init";

  initial begin
    force s = {t, "c"};
    #1 $display("forced: %s", s);
    t = "wxyz";
    #1 $display("t changed: %s", s);
    s = "written";
    #1 $display("written while forced: %s", s);
    release s;
    #1 $display("released: %s", s);
  end
endmodule
