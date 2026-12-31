// The state element q[2] fixes the argument q[1], which fixes the argument q[0].
// The size guard removes the constraint that would select q[3].
module queue_foreach;
  int q[$] = '{900, 901, 30};
  int ok;

  initial begin
    ok = std::randomize(q[0], q[1]) with {
      foreach (q[i]) (i < q.size() - 1) -> q[i+1] == q[i] + 4;
    };
    $display("ok=%0d size=%0d q=%0d %0d %0d", ok, q.size(), q[0], q[1], q[2]);
  end
endmodule
