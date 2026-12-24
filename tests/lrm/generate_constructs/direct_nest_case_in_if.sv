// 27.5: a case-generate that is the only item of an if branch is directly nested.
module m #(parameter P = 0, Q = 0);
  if (P == 1)
    case (Q)
      0: begin : u
        int v = 10;
      end
      default: begin : u
        int v = 11;
      end
    endcase
  else begin : u
    int v = 20;
  end
endmodule

module top;
  m #(1, 0) a();
  m #(1, 5) b();
  m #(2, 0) c();
  initial $display("%0d %0d %0d", a.u.v, b.u.v, c.u.v);
endmodule
