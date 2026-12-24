// A label on a loop that declares its variables names the implicit block of the
// loop; on any other loop it makes a named block. Either way it is one level.
module m;
  int a[1];
  int j;
  initial begin : b
    l1: for (int i = 0; i < 1; i++) $display("%m");
    l2: foreach (a[i]) $display("%m");
    l3: for (j = 0; j < 1; j++) $display("%m");
    l4: for (int i = 0; i < 1; i++) begin : body
      int v;
      v = 7;
      $display("%m");
    end
    $display("%0d", m.b.l4.body.v);
  end
endmodule
