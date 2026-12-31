// Two loop variables select pairs of arguments. The guard j != i removes the
// constraints that compare an element with itself (18.5.7.1, 18.5.12).
// Many solutions exist, so only properties of every solution are counted.
module pairwise_distinct;
  int a[3];
  int ok;
  int good = 0;

  initial begin
    repeat (10) begin
      a = '{0, 0, 0};
      ok = std::randomize(a[0], a[1], a[2]) with {
        foreach (a[i]) a[i] inside {[0:2]};
        foreach (a[i]) foreach (a[j]) if (j != i) a[i] != a[j];
      };
      if (ok == 1 && a[0] != a[1] && a[0] != a[2] && a[1] != a[2]
          && a[0] inside {[0:2]} && a[1] inside {[0:2]} && a[2] inside {[0:2]})
        good++;
    end
    $display("good=%0d", good);
  end
endmodule
