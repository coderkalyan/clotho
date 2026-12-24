// An input argument of type event is a handle to the actual event, so
// triggering the actual samples the instance.
module top;
  event e1, e2;
  bit x;
  covergroup cg (event e) @(e);
    one: coverpoint x { bins b = {1}; }
  endgroup
  cg a = new(e1);
  cg b = new(e2);
  initial begin
    x = 1;
    #1 -> e2;
    #1 $display("e2: a=%0.0f b=%0.0f", a.one.get_inst_coverage(), b.one.get_inst_coverage());
    #1 -> e1;
    #1 $display("e1: a=%0.0f b=%0.0f", a.one.get_inst_coverage(), b.one.get_inst_coverage());
  end
endmodule
