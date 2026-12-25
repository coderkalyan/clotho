// A named fork is a scope for %m in each instance: around nested blocks, and
// for a join_none child that prints after its parent has ended.
module leaf #(parameter int T = 0);
  initial begin : outer
    fork : FN
      #(T + 2) $display("join_none %m");
    join_none
    fork : F1
      fork : F2
        begin : B
          #(T + 1) $display("nested %m");
        end
      join
    join
  end
endmodule

module top;
  leaf #(0) a ();
  leaf #(10) b ();
endmodule
