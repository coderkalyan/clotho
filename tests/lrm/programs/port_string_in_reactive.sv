// 24.3.2, 23.3.3: a design string connected to a program output port is updated
// in the reactive region set, so the program sees the new value after #0.
module top;
  string s;
  p p_i(s);
endmodule

program p(output string os);
  initial begin
    #5 os = "new";
    #0 $display("s=%s", top.s);
  end
endprogram
