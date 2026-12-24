// Which instances a block event samples. A method samples the embedded
// covergroup of the object it ran on; a static method, or a task outside the
// class, samples every object's. h.go is the method of the object that h refers
// to at the call.
module top;
  int k;
  bit [2:0] y;
  task t;
    k = k + 1;
  endtask
  class C;
    bit v = 1;
    int n;
    static int s;
    function void go();
      n = n + 1;
    endfunction
    static function void sgo();
      s = s + 1;
    endfunction
    covergroup own @@(end go);
      hit: coverpoint v { bins b = {1}; }
    endgroup
    covergroup by_static @@(end sgo);
      hit: coverpoint v { bins b = {1}; }
    endgroup
    covergroup by_task @@(end top.t);
      hit: coverpoint v { bins b = {1}; }
    endgroup
    function new();
      own = new;
      by_static = new;
      by_task = new;
    endfunction
  endclass
  C a, b, h;
  covergroup by_handle @@(end h.go);
    is1: coverpoint y { bins b = {1}; }
    is2: coverpoint y { bins b = {2}; }
    is3: coverpoint y { bins b = {3}; }
    is4: coverpoint y { bins b = {4}; }
  endgroup
  by_handle g;
  initial begin
    a = new;
    b = new;
    h = a;
    g = new;
    a.go();
    $display("a.go: a=%0.0f b=%0.0f", a.own.hit.get_inst_coverage(), b.own.hit.get_inst_coverage());
    C::sgo();
    $display("static: a=%0.0f b=%0.0f", a.by_static.hit.get_inst_coverage(),
             b.by_static.hit.get_inst_coverage());
    t();
    $display("task: a=%0.0f b=%0.0f", a.by_task.hit.get_inst_coverage(),
             b.by_task.hit.get_inst_coverage());
    y = 1;
    a.go();
    y = 2;
    b.go();
    h = b;
    y = 3;
    a.go();
    y = 4;
    b.go();
    $display("h=a: a.go=%0.0f b.go=%0.0f", g.is1.get_inst_coverage(), g.is2.get_inst_coverage());
    $display("h=b: a.go=%0.0f b.go=%0.0f", g.is3.get_inst_coverage(), g.is4.get_inst_coverage());
  end
endmodule
