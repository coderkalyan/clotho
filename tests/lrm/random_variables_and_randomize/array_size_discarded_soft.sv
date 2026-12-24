// 18.4: an array whose size is constrained only by discarded soft constraints
// is not resized.
class C;
  rand bit [7:0] d [];
  constraint k { soft d.size == 5; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.d = new [2];
    ok = p.randomize() with { disable soft d.size; };
    $display("discarded: ok=%0d size=%0d", ok, p.d.size());
    ok = p.randomize();
    $display("kept: ok=%0d size=%0d", ok, p.d.size());
  end
endmodule
