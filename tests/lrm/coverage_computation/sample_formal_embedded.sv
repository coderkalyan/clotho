// 19.8.1, 19.4: in an embedded covergroup a sample() formal hides the class property of the
// same name, and other properties are those of the object that holds the covergroup.
module t;
  class C;
    int x = 1;
    int y;
    covergroup cg with function sample (int x);
      f: coverpoint x { bins b = {2}; }
      p: coverpoint y { bins b = {5}; }
    endgroup
    function new(int y0);
      y = y0;
      cg = new;
    endfunction
  endclass
  C o1, o2;
  initial begin
    o1 = new(5);
    o2 = new(6);
    o1.cg.sample(2);
    o2.cg.sample(2);
    $display("formal o1 %0.2f o2 %0.2f", o1.cg.f.get_inst_coverage(),
             o2.cg.f.get_inst_coverage());
    $display("property o1 %0.2f o2 %0.2f", o1.cg.p.get_inst_coverage(),
             o2.cg.p.get_inst_coverage());
  end
endmodule
