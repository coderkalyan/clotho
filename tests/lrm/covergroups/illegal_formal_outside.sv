// A covergroup's formal arguments cannot be named from outside it.
module top;
  covergroup cg (int want);
    option.weight = want;
    is1: coverpoint want { bins b = {1}; }
  endgroup
  cg c;
  initial begin
    c = new(3);
    $display("%0d", c.want);
  end
endmodule
