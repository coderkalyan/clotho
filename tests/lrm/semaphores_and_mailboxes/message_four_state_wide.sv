// 15.4.3, 15.4.5: a message can be any singular expression. All bits of a wide
// vector arrive, x and z included.
module top;
  mailbox m = new;
  logic [99:0] sent, v;

  initial begin
    sent = {4'b10xz, 92'd5, 4'bzx01};
    m.put(sent);
    m.get(v);
    $display("%b %0d %b", v[99:96], v[95:4], v[3:0]);
  end
endmodule
