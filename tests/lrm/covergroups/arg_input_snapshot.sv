// An input argument keeps the value passed to new.
module top;
  bit [1:0] v;
  covergroup cg (
    input bit [1:0] q
  );
    is1: coverpoint q { bins b = {1}; }
    is2: coverpoint q { bins b = {2}; }
  endgroup
  cg c;
  initial begin
    v = 1;
    c = new(v);
    v = 2;
    c.sample();
    $display("1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());
  end
endmodule
