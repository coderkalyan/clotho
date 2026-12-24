// 27.3, 27.5: an alternative can list several values; default applies only if none matches,
// wherever it is, and needs no colon.
module m #(parameter P = 0, T = 0);
  case (P)
    default begin : u
      initial #T $display("%0d default", P);
    end
    1, 2: begin : u
      initial #T $display("%0d low", P);
    end
    3: begin : u
      initial #T $display("%0d three", P);
    end
  endcase
endmodule

module top;
  m #(0, 1) a();
  m #(1, 2) b();
  m #(2, 3) c();
  m #(3, 4) d();
endmodule
