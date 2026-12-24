// 19.8: set_inst_name() sets the name of the instance it is called on.
module t;
  int v;
  covergroup cg (string s);
    option.name = s;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g1 = new("one");
  cg g2 = new("two");
  initial begin
    g1.set_inst_name("uno");
    $display("%s %s", g1.option.name, g2.option.name);
  end
endmodule
