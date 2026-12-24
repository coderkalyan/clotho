// A module holds zero or more items, of any kind and in any order, null items too.
module empty;
endmodule

module child;
  parameter int P = 1;
endmodule

module top;
  ;
  empty e();
  child c();
  defparam c.P = 7;
  wire y;
  (* keep *) and g(y, 1'b1, 1'b1);
  generate
    if (1) begin : branch
      wire [1:0] w = 2'b10;
    end
  endgenerate;
  initial begin
    #1;
    $display("%0d %b %b %0d", c.P, y, branch.w, twice(4));
    $finish;
  end
  function automatic int twice(input int x);
    return 2 * x;
  endfunction
  final $display("final");
  ;
endmodule
