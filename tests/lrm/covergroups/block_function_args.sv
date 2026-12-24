// The begin event of a function called in an expression comes at each call,
// just before the first statement, when the arguments hold the values passed.
module top;
  covergroup cg @@(begin f);
    is2: coverpoint f.v { bins b = {2}; }
    is3: coverpoint f.v { bins b = {3}; }
    others: coverpoint f.v { bins b = {0, 1}; }
  endgroup
  cg c = new;
  int y;
  function int f(int v);
    f = v + 10;
    v = 1;
  endfunction
  initial begin
    y = f(2);
    $display("f(2)=%0d: 2=%0.0f 3=%0.0f", y, c.is2.get_inst_coverage(), c.is3.get_inst_coverage());
    y = f(3);
    $display("f(3)=%0d: 2=%0.0f 3=%0.0f", y, c.is2.get_inst_coverage(), c.is3.get_inst_coverage());
    $display("others=%0.0f", c.others.get_inst_coverage());
  end
endmodule
