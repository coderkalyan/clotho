// unique {a} covers every element of a (18.5.4). The state variables a[1] and
// a[2] leave 2 as the only value for the random a[0].
module array_unique;
  int a[3] = '{1, 1, 3};
  int ok;

  initial begin
    ok = std::randomize(a[0]) with {
      a[0] inside {[1:3]};
      unique {a};
    };
    $display("ok=%0d a=%0d %0d %0d", ok, a[0], a[1], a[2]);
  end
endmodule
