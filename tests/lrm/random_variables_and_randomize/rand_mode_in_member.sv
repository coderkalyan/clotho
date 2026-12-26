// 18.8, 18.5.8: a call on the container respects the modes inside each contained
// object, and those are separate for two objects of one class. Turning a handle
// on does not turn on the variables of its object. Each line tells which
// variables changed in 20 calls. A correct simulator fails with probability
// 4 * 2**-640.
class Child;
  rand int v, w;
endclass

class Parent;
  rand Child a = new;
  rand Child b = new;
  rand int x;
endclass

module top;
  typedef bit [4:0][31:0] values_t;

  Parent p = new;

  function automatic values_t values();
    return {p.a.v, p.a.w, p.b.v, p.b.w, p.x};
  endfunction

  task phase(string tag);
    values_t old_values, new_values;
    bit [4:0] c;
    int ok;
    ok = 0;
    c = 0;
    repeat (20) begin
      old_values = values();
      ok += p.randomize();
      new_values = values();
      for (int i = 0; i < 5; i++)
        if (new_values[i] != old_values[i]) c[i] = 1;
    end
    $display("%s: ok=%0d a.v=%b a.w=%b b.v=%b b.w=%b x=%b", tag, ok, c[4], c[3],
             c[2], c[1], c[0]);
  endtask

  initial begin
    p.a.v.rand_mode(0);
    p.b.w.rand_mode(0);
    phase("a.v and b.w off");
    p.rand_mode(0);
    p.a.rand_mode(1);
    phase("container off, a on");
  end
endmodule
