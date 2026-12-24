// 27.5: an if-generate that is the only item of a case alternative is directly nested.
module m #(parameter P = 0, Q = 0);
  case (P)
    0:
      if (Q == 1) begin : u
        int v = 1;
      end
      else begin : u
        int v = 2;
      end
    default: begin : u
      int v = 3;
    end
  endcase
endmodule

module top;
  m #(0, 1) a();
  m #(0, 0) b();
  m #(4, 0) c();
  initial $display("%0d %0d %0d", a.u.v, b.u.v, c.u.v);
endmodule
