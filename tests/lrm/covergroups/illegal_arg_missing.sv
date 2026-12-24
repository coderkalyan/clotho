// new must be given every argument that has no default.
module top;
  covergroup cg (int want);
    is1: coverpoint want { bins b = {1}; }
  endgroup
  cg c;
  initial begin
    c = new;
    $display("not reached");
  end
endmodule
