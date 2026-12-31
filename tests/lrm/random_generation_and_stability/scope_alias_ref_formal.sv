// Two names with one `ref` formal as their root differ only in their indexes, so they are one
// variable where the index values are equal (13.5.2, 18.12.1).
module ref_formal;
  int m[2] = '{900, 901};

  task automatic fill(ref int a[2]);
    int ok, k = 0;
    repeat (2) begin
      ok = std::randomize(a[0]) with { foreach (a[i]) if (i == 0) a[i] == 5; };
      $display("foreach %0d %0d %0d", ok, a[0], a[1]);
      ok = std::randomize(a[0]) with { a[k] == 5; };
      $display("variable %0d %0d %0d", ok, a[0], a[1]);
    end
  endtask

  initial fill(m);
endmodule
