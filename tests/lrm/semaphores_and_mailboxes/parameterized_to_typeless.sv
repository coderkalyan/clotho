// 15.4.9, G.4, 8.25: the typeless mailbox is a specialization of its own, not a base of the others.
module top;
  mailbox m;
  mailbox #(int) m_int;

  initial begin
    m_int = new;
    m = m_int;
    $display("num: %0d", m_int.num());
  end
endmodule
