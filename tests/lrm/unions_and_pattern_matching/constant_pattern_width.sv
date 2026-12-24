module test;
  typedef union tagged packed { void None; bit [7:0] Num; } u_t;
  u_t v = tagged Num 8'hff;
  bit [7:0] b = 8'hff;

  initial begin
    if (b matches -1) $display("value matches");
    else $display("value differs");
    if (v matches tagged Num -1) $display("member matches");
    else $display("member differs");
  end
endmodule
