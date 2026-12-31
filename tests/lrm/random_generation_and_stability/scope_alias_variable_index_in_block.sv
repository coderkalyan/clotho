// a[k] is the argument a[1] when k is 1, and a state variable otherwise. The
// same call runs with each k.
module variable_index_in_block;
  int a[3];
  int ok;

  initial
    for (int k = 0; k < 3; k++) begin
      a = '{10, 25, 30};
      ok = std::randomize(a[1]) with {
        a[1] inside {[0:50]};
        a[k] + a[1] == 40;
      };
      $display("k=%0d ok=%0d a=%0d %0d %0d", k, ok, a[0], a[1], a[2]);
    end
endmodule
