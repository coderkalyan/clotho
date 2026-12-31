// The argument a[k] is the element that k selects when the call runs. The
// constant select a[1] is random only when k is 1.
module variable_index_in_argument;
  int a[3];
  int ok;

  initial
    for (int k = 0; k < 3; k++) begin
      a = '{10, 25, 30};
      ok = std::randomize(a[k]) with {
        a[k] inside {[0:50]};
        a[1] + a[k] == 40;
      };
      $display("k=%0d ok=%0d a=%0d %0d %0d", k, ok, a[0], a[1], a[2]);
    end
endmodule
