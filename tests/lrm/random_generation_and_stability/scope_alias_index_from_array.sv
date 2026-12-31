// The index can itself be an element of a state array.
module index_from_array;
  int a[3] = '{900, 901, 902};
  int perm[3] = '{2, 0, 1};
  int ok;

  initial begin
    ok = std::randomize(a[0], a[1], a[2]) with {
      foreach (perm[i]) a[perm[i]] == 10 + i;
    };
    $display("ok=%0d a=%0d %0d %0d", ok, a[0], a[1], a[2]);
  end
endmodule
