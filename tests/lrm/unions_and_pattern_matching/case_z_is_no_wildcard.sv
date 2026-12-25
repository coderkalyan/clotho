module test;
  typedef union tagged packed { void Nop; logic [3:0] Op; } u_t;
  u_t v = tagged Op 4'b1010;

  initial begin
    case (v) matches
      tagged Op 4'b1??? : $display("wildcard");
      default           : $display("default");
    endcase
  end
endmodule
