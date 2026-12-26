// 18.5.8, 18.4: a call randomizes the object it is made on and every object
// reached from there through active rand handles: at any depth, in arrays,
// through a static handle, and through a handle that only the class of the
// object declares. Objects behind an inactive or nonrandom handle, and the
// container of the starting object, are left alone. No handle changes. Each line
// tells which objects changed in 20 calls. A correct simulator fails with
// probability below 1e-190.
class Leaf;
  rand int v;
endclass

class Mid;
  rand Leaf leaf = new;
  rand int v;
endclass

class Wide extends Mid;
  rand Leaf extra = new;
endclass

class Root;
  rand Mid mid;
  rand Mid off = new;
  rand Leaf arr [3];
  rand Leaf none;
  static rand Leaf common = new;
  Mid plain = new;
  function new();
    for (int i = 0; i < 2; i++) arr[i] = new;
  endfunction
endclass

module top;
  typedef bit [9:0][31:0] values_t;

  Root r = new;
  Wide w = new;
  Leaf arr_0, arr_1;

  function automatic values_t values();
    return {w.v, w.leaf.v, w.extra.v, arr_0.v, arr_1.v, Root::common.v, r.off.v,
            r.off.leaf.v, r.plain.v, r.plain.leaf.v};
  endfunction

  task phase(string tag, bit from_root);
    values_t old_values, new_values;
    bit [9:0] c;
    int ok;
    ok = 0;
    c = 0;
    repeat (20) begin
      old_values = values();
      if (from_root) ok += r.randomize();
      else ok += w.randomize();
      new_values = values();
      for (int i = 0; i < 10; i++)
        if (new_values[i] != old_values[i]) c[i] = 1;
    end
    $display("%s: ok=%0d", tag, ok);
    $display("  mid=%b mid.leaf=%b mid.extra=%b", c[9], c[8], c[7]);
    $display("  arr=%b %b common=%b", c[6], c[5], c[4]);
    $display("  off=%b off.leaf=%b plain=%b plain.leaf=%b", c[3], c[2], c[1], c[0]);
  endtask

  initial begin
    r.mid = w;
    arr_0 = r.arr[0];
    arr_1 = r.arr[1];
    r.off.rand_mode(0);
    phase("from the root", 1);
    phase("from mid", 0);
    $display("same handles %b, still null %b",
             r.mid == w && r.arr[0] == arr_0 && r.arr[1] == arr_1, r.none == null && r.arr[2] == null);
  end
endmodule
