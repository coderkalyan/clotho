// 27.4 Example 5: each level adds the block's name, with [genvar value] for a loop.
module leaf;
  function void show();
    $display("%m");
  endfunction
endmodule

module top;
  genvar i, j, k;
  for (i = 0; i < 2; i++) begin : B1
    leaf N1();
    for (j = 0; j < 2; j++) begin : B2
      leaf N2();
    end
    if (i > 0) begin : B3
      for (k = 0; k < 2; k++) begin : B4
        leaf N3();
      end
    end
  end
  initial begin
    B1[0].N1.show();
    B1[1].B2[0].N2.show();
    B1[1].B3.B4[1].N3.show();
  end
endmodule
