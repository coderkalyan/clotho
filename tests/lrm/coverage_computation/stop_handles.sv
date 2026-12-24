// 19.8, 19.4: stop() acts on the instance its handle refers to, in a class method and
// through an array element; the type coverage is over the covergroups of all objects.
module t;
  int v;
  class C;
    int x;
    covergroup cg;
      cp: coverpoint x { bins b[] = {[0:1]}; }
    endgroup
    function new();
      cg = new;
    endfunction
    function void halt();
      cg.stop();
    endfunction
  endclass
  covergroup cv;
    p: coverpoint v { bins b[] = {[0:1]}; }
  endgroup
  C o1, o2;
  cv arr[2];
  initial begin
    o1 = new;
    o2 = new;
    o1.halt();
    o1.cg.sample();
    o2.cg.sample();
    $display("objects o1 %0.2f o2 %0.2f", o1.cg.get_inst_coverage(),
             o2.cg.get_inst_coverage());
    $display("type over objects %0.2f", o1.cg.get_coverage());
    arr[0] = new;
    arr[1] = new;
    arr[1].p.stop();
    arr[0].sample();
    arr[1].sample();
    $display("array [0] %0.2f [1] %0.2f", arr[0].p.get_inst_coverage(),
             arr[1].p.get_inst_coverage());
  end
endmodule
