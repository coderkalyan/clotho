// 8.25: a class can leave out parameter defaults; a specialization then overrides at
// least the parameters without one.
class D #(type T, int n, int m = 3);
  T v;
  function void show();
    $display("%0d %0d %0d", $bits(v), n, m);
  endfunction
endclass

module t;
  D #(byte, 2) a = new;
  D #(.n(4), .T(shortint), .m(5)) b = new;
  initial begin
    a.show();
    b.show();
  end
endmodule
