// 19.7: at_least of a cross: the covergroup's if it sets none, or its own, here the value
// that is also the default. Assigned after a hit, it is compared with the hits so far,
// raised or lowered.
module t;
  bit x;
  covergroup defined;
    option.at_least = 2;
    a: coverpoint x { bins z = {0}; }
    b: coverpoint x { bins z = {0}; }
    c: cross a, b;
    d: cross a, b { option.at_least = 1; }
  endgroup
  covergroup assigned;
    a: coverpoint x { bins z = {0}; }
    b: coverpoint x { bins z = {0}; }
    c: cross a, b;
  endgroup
  defined g;
  assigned h;
  initial begin
    g = new;
    h = new;
    x = 0;
    g.sample();
    h.sample();
    $display("defined, 1 hit: inherited %0.2f, own %0.2f",
             g.c.get_inst_coverage(), g.d.get_inst_coverage());
    $display("assigned, 1 hit, at_least 1: %0.2f", h.c.get_inst_coverage());
    h.c.option.at_least = 2;
    $display("assigned, 1 hit, at_least 2: %0.2f", h.c.get_inst_coverage());
    g.sample();
    h.sample();
    $display("defined, 2 hits: inherited %0.2f, own %0.2f",
             g.c.get_inst_coverage(), g.d.get_inst_coverage());
    $display("assigned, 2 hits, at_least 2: %0.2f", h.c.get_inst_coverage());
    h.c.option.at_least = 3;
    $display("assigned, 2 hits, at_least 3: %0.2f", h.c.get_inst_coverage());
    h.c.option.at_least = 2;
    $display("assigned, 2 hits, at_least 2 again: %0.2f", h.c.get_inst_coverage());
  end
endmodule
