class C;
  local rand bit [3:0] secret;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize(secret);
  end
endmodule
