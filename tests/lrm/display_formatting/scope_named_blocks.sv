// %m includes every enclosing named block, whether the name follows the
// keyword or precedes it as a label. An unnamed block without declarations is
// not a scope and adds nothing.
module top;
  initial begin : outer
    $display("%m");
    begin : inner
      $display("%m");
    end
    begin
      $display("%m");
    end
    fork : par
      $display("%m");
    join
    labelled: begin
      $display("%m");
    end
  end
endmodule
