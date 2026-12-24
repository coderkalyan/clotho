module top;
  string s = "abc";
  task automatic change(const ref string r);
    r.putc(0, "x");
  endtask
  initial change(s);
endmodule
