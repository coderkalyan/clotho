// 23.9: the declarations of the duplicate_* designs, with a name for each item.
module leaf;
endmodule

module top;
  int x;
  task t; endtask

  wire w;
  and g1(w, 1'b1, 1'b1);

  int z;
  initial begin : b
    z = 1;
  end

  leaf u();

  if (0) begin : g
    int x;
    int y;
  end

  initial begin
    #1;
    $display("%0d %0d %0d", x, w, z);
  end
endmodule
