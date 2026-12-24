// 10.9.2: type and default keys apply to an unmatched array member by the rules for arrays.
module top;
  struct { byte k; int a [2]; } s;
  initial begin
    s = '{int:3, default:1};
    $display("k=%0d a=%0d,%0d", s.k, s.a[0], s.a[1]);
  end
endmodule
