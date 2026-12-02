// m_vcall: virtual method dispatch over a class hierarchy (tier 1 micro).
//
//   base -> mid -> sub_a -> leaf0..leaf3     (4 levels below `base` for the leaves)
//                \-> sub_b -> leaf4..leaf7
//
// f() is overridden at every level; most overrides call super.f(). NOBJ=24 handles in an
// unpacked array hold objects of 12 dynamic types (base, mid, sub_a, sub_b, leaf0..leaf7,
// round robin), so the call site is megamorphic. The hot loop makes PER virtual calls per
// clock edge and folds the results into a running 32-bit checksum.
//
// Expected final line: see ref.py (independent pure-Python model of the arithmetic).

class base;
  bit [31:0] salt;
  function new(bit [31:0] s);
    salt = s;
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    return x * 3 + salt;
  endfunction
endclass

class mid extends base;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    return super.f(x) ^ (x >> 3);
  endfunction
endclass

class sub_a extends mid;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    return super.f(x) + (x << 5);
  endfunction
endclass

class sub_b extends mid;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    return super.f(x) - 32'h9E37;
  endfunction
endclass

class leaf0 extends sub_a;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    return super.f(x) ^ salt;
  endfunction
endclass

class leaf1 extends sub_a;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    return super.f(x) + salt * x;
  endfunction
endclass

class leaf2 extends sub_a;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    bit [31:0] t;
    t = super.f(x);
    return {t[26:0], t[31:27]};
  endfunction
endclass

class leaf3 extends sub_a;  // inherits sub_a::f unchanged
  function new(bit [31:0] s);
    super.new(s);
  endfunction
endclass

class leaf4 extends sub_b;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    return super.f(x) ^ (x << 7);
  endfunction
endclass

class leaf5 extends sub_b;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    bit [31:0] t;
    t = super.f(x);
    return {t[26:0], t[31:27]};
  endfunction
endclass

class leaf6 extends sub_b;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    return super.f(x) + salt;
  endfunction
endclass

class leaf7 extends sub_b;
  function new(bit [31:0] s);
    super.new(s);
  endfunction
  virtual function bit [31:0] f(bit [31:0] x);
    return ~super.f(x);
  endfunction
endclass

module top;
  localparam int NOBJ = 24;
  localparam int PER = 32;  // virtual calls per clock edge
  localparam int CYCLES = 20000000;

  reg clk = 1'b0;
  always #5 clk = ~clk;

`ifdef BENCH_MARKS
  bench_marker bench_marker_i (.clk(clk));
`endif

  base objs[NOBJ];
  bit [31:0] acc = 32'd1;
  bit [31:0] cnt = 32'd0;
  bit [31:0] v;
  bit [31:0] s;
  int cyc = 0;

  initial begin
    for (int i = 0; i < NOBJ; i++) begin
      s = i * 32'h9E3779B1 + 32'd12345;
      case (i % 12)
        0: objs[i] = base::new(s);
        1: objs[i] = mid::new(s);
        2: objs[i] = sub_a::new(s);
        3: objs[i] = sub_b::new(s);
        4: objs[i] = leaf0::new(s);
        5: objs[i] = leaf1::new(s);
        6: objs[i] = leaf2::new(s);
        7: objs[i] = leaf3::new(s);
        8: objs[i] = leaf4::new(s);
        9: objs[i] = leaf5::new(s);
        10: objs[i] = leaf6::new(s);
        default: objs[i] = leaf7::new(s);
      endcase
    end
  end

  always @(posedge clk) begin
    if (cyc == CYCLES) begin
      $display("m_vcall calls=%0d acc=%08x", cnt, acc);
      $finish;
    end else begin
      for (int j = 0; j < PER; j++) begin
        v = objs[cnt%NOBJ].f(acc ^ cnt);
        acc = acc * 31 + v;
        cnt = cnt + 1;
      end
      cyc = cyc + 1;
    end
  end
endmodule
