// a[i-1] is an argument for i > 0. For i == 0 the guard removes the constraint
// that would select a[-1] (18.5.7.1).
module guarded_neighbor;
  int a[3] = '{900, 901, 902};
  int ok;

  initial begin
    ok = std::randomize(a[0], a[1], a[2]) with {
      foreach (a[i]) {
        i == 0 -> a[i] == 3;
        i > 0 -> a[i] == a[i-1] + 2;
      }
    };
    $display("ok=%0d a=%0d %0d %0d", ok, a[0], a[1], a[2]);
  end
endmodule
