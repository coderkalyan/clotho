// 8.22: one call site calls the method of whatever object the element holds at that
// moment.
module t;
  virtual class BasePacket;
    pure virtual function string send();
  endclass

  class EtherPacket extends BasePacket;
    virtual function string send();
      return "ether";
    endfunction
  endclass

  class TokenPacket extends BasePacket;
    virtual function string send();
      return "token";
    endfunction
  endclass

  class GPSPacket extends EtherPacket;
    virtual function string send();
      return "gps";
    endfunction
  endclass

  initial begin
    BasePacket packets [3];
    EtherPacket ep;
    TokenPacket tp;
    GPSPacket gp;
    ep = new;
    tp = new;
    gp = new;
    packets[0] = ep;
    packets[1] = tp;
    packets[2] = gp;
    for (int pass = 0; pass < 2; pass++) begin
      for (int i = 0; i < 3; i++)
        $display("%0d %0d %s", pass, i, packets[i].send());
      packets[0] = tp;
      packets[1] = ep;
    end
  end
endmodule
