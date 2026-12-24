// 23.6: a named action block is a level of the path, below the assertion's label if any.
module top;
  initial begin : b1
    a1: assert (1) begin : b2
      int d;
      d = 1;
    end
    assert (1) begin : b3
      int d;
      d = 2;
    end
  end

  initial begin
    #1;
    $display("labeled %0d", top.b1.a1.b2.d);
    $display("unlabeled %0d", top.b1.b3.d);
  end
endmodule
