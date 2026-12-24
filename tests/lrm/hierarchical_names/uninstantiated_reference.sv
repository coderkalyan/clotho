// 27.3: a path in a generate block that is not instantiated is never resolved.
module child #(parameter bit ON = 0);
  if (ON) begin : g
    int v = 1;
  end
  if (ON) begin : show
    initial begin
      #1;
      $display("%0d", g.v);
    end
  end
endmodule

module top;
  child #(0) a();
  child #(1) b();
endmodule
