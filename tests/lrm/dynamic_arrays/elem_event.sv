// 7.5.1, Table 6-7: each new event element is a new event, distinct from the others.
module test;
  event e[];
  initial begin
    e = new[2];
    -> e[1];
    $display("%b %b", e[0].triggered, e[1].triggered);
  end
endmodule
