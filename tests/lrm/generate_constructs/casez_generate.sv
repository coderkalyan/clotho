// 27.3: a case-generate is written with case; casez is only a procedural statement.
module top;
  casez (2'b10) 2'b10: begin : u end endcase
endmodule
