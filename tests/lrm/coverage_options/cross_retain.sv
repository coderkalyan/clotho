// Table 19-1, Table 19-2: cross_retain_auto_bins = 0 removes the automatic bins of a cross
// that has an explicit bin, leaving its user-defined bins. ignore_bins and illegal_bins
// are not such bins. A cross may set the option against the covergroup's value.
// Without the option there are four products; <1,1> is sampled.
module t;
  bit x, y;
  covergroup drop;
    option.cross_retain_auto_bins = 0;
    a: coverpoint x;
    b: coverpoint y;
    e: cross a, b { bins zz = binsof(a) intersect {0} && binsof(b) intersect {0}; }
    n: cross a, b;
    ig: cross a, b {
      ignore_bins zo = binsof(a) intersect {0} && binsof(b) intersect {1};
    }
    il: cross a, b {
      illegal_bins zo = binsof(a) intersect {0} && binsof(b) intersect {1};
    }
    own: cross a, b {
      option.cross_retain_auto_bins = 1;
      bins zz = binsof(a) intersect {0} && binsof(b) intersect {0};
    }
  endgroup
  covergroup keep;
    a: coverpoint x;
    b: coverpoint y;
    e: cross a, b { bins zz = binsof(a) intersect {0} && binsof(b) intersect {0}; }
    own: cross a, b {
      option.cross_retain_auto_bins = 0;
      bins zz = binsof(a) intersect {0} && binsof(b) intersect {0};
    }
  endgroup
  drop d;
  keep k;
  real r;
  int covered, total;
  initial begin
    d = new;
    k = new;
    x = 1;
    y = 1;
    d.sample();
    k.sample();
    r = d.e.get_inst_coverage(covered, total);
    $display("group 0, explicit bin: %0d of %0d", covered, total);
    r = d.n.get_inst_coverage(covered, total);
    $display("group 0, no bins: %0d of %0d", covered, total);
    r = d.ig.get_inst_coverage(covered, total);
    $display("group 0, only ignore_bins: %0d of %0d", covered, total);
    r = d.il.get_inst_coverage(covered, total);
    $display("group 0, only illegal_bins: %0d of %0d", covered, total);
    r = d.own.get_inst_coverage(covered, total);
    $display("group 0, cross 1, explicit bin: %0d of %0d", covered, total);
    r = k.e.get_inst_coverage(covered, total);
    $display("default, explicit bin: %0d of %0d", covered, total);
    r = k.own.get_inst_coverage(covered, total);
    $display("default, cross 0, explicit bin: %0d of %0d", covered, total);
  end
endmodule
