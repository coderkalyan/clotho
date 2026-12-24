// 19.8.1, 19.5: a coverpoint expression may select from a sample() formal, and all bits of
// a wide formal are sampled.
module t;
  class Txn;
    int addr;
  endclass
  typedef struct packed {
    bit [3:0] kind;
    bit [3:0] len;
  } hdr_t;
  localparam bit [99:0] P = (100'd1 << 80) | 100'd5;
  localparam bit [99:0] Q = (100'd1 << 81) | 100'd5;
  covergroup cg with function sample (Txn x, hdr_t h, bit [99:0] w);
    property_cp: coverpoint x.addr { bins b = {5}; }
    member_cp: coverpoint h.kind { bins b = {3}; }
    wide_cp: coverpoint w { bins p = {P}; bins q = {Q}; }
  endgroup
  cg g = new;
  Txn o = new;
  hdr_t s;
  initial begin
    o.addr = 5;
    s.kind = 3;
    s.len = 7;
    g.sample(o, s, P);
    $display("class property %0.2f", g.property_cp.get_inst_coverage());
    $display("packed structure member %0.2f", g.member_cp.get_inst_coverage());
    $display("100 bits, one value %0.2f", g.wide_cp.get_inst_coverage());
    g.sample(o, s, Q);
    $display("100 bits, both values %0.2f", g.wide_cp.get_inst_coverage());
  end
endmodule
